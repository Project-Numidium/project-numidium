import { ComponentFixture, TestBed } from '@angular/core/testing';
import { provideRouter } from '@angular/router';
import { Sidebar } from './sidebar';

describe('Sidebar', () => {
  let component: Sidebar;
  let fixture: ComponentFixture<Sidebar>;

  beforeEach(async () => {
    await TestBed.configureTestingModule({
      imports: [Sidebar],
      providers: [provideRouter([])],
    }).compileComponents();

    fixture = TestBed.createComponent(Sidebar);
    component = fixture.componentInstance;
    await fixture.whenStable();
  });

  it('should create', () => {
    expect(component).toBeTruthy();
  });

  it('links to both the base class and its descendants', () => {
    const sidebar: HTMLElement = fixture.nativeElement;
    const widget = sidebar.querySelector('a[href="/reference/classes/Widget"]');
    const branch = widget?.closest('.parent-object-link-wrapper');
    expect(branch?.querySelector('a[href="/reference/classes/ImageLabel"]')?.textContent).toBe('ImageLabel');
    expect(branch?.querySelector('a[href="/reference/classes/UserInputService"]')).toBeNull();
  });

  it('groups services under Classes and keeps aliases directly in Classes', () => {
    const sidebar: HTMLElement = fixture.nativeElement;
    const panel = (title: string) => Array.from(sidebar.querySelectorAll('.panel-title'))
      .find(label => label.textContent === title)?.closest('app-expansion-panel');

    const classes = panel('Classes');
    const services = panel('Services');
    expect(services?.parentElement?.closest('app-expansion-panel')).toBe(classes);
    expect(services?.querySelector('a[href="/reference/classes/UserInputService"]')?.textContent).toBe('UserInputService');
    const alias = sidebar.querySelector('a[href="/reference/classes/CursorOptions"]');
    expect(alias?.closest('app-expansion-panel')).toBe(classes);
  });

  it('groups Morrowind UI under Lua Interfaces', () => {
    const sidebar: HTMLElement = fixture.nativeElement;
    const button = sidebar.querySelector('a[href="/reference/interfaces/Button"]');
    const theme = button?.closest('app-expansion-panel');
    expect(theme?.querySelector('.panel-title')?.textContent).toBe('Morrowind UI');
    const interfaces = theme?.parentElement?.closest('app-expansion-panel');
    expect(interfaces?.querySelector('.panel-title')?.textContent).toBe('Lua Interfaces');
    expect(theme?.querySelector('a[href="/reference/interfaces/MorrowindUI"]')).toBeTruthy();
    expect(theme?.querySelector('a[href="/reference/interfaces/Picker"]')).toBeTruthy();
  });

  it('toggles the classes panel', () => {
    const sidebar: HTMLElement = fixture.nativeElement;
    const widget = sidebar.querySelector('a[href="/reference/classes/Widget"]');
    const toggle = widget?.closest('app-expansion-panel')?.querySelector('button');
    expect(toggle?.getAttribute('aria-expanded')).toBe('false');
    toggle?.click();
    fixture.detectChanges();
    expect(toggle?.getAttribute('aria-expanded')).toBe('true');
  });

  it('links to every declaration exactly once', async () => {
    const { default: spec } = await import('../../../../../luau-spec/dist/numidium-v2.json');
    const sidebar: HTMLElement = fixture.nativeElement;
    const links = sidebar.querySelectorAll('a[href^="/reference/"]');
    expect(Array.from(links, link => link.getAttribute('href')!.split('/').pop()).sort())
      .toEqual(spec.declarations.map(d => d.name).sort());
  });
});
