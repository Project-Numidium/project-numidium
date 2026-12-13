import { ComponentFixture, TestBed } from '@angular/core/testing';
import { provideRouter } from '@angular/router';
import { ReferencePage } from './reference-page';

describe('ReferencePage', () => {
  let component: ReferencePage;
  let fixture: ComponentFixture<ReferencePage>;

  beforeEach(async () => {
    await TestBed.configureTestingModule({
      imports: [ReferencePage],
      providers: [provideRouter([])],
    }).compileComponents();

    fixture = TestBed.createComponent(ReferencePage);
    component = fixture.componentInstance;
    await fixture.whenStable();
  });

  it('should create', () => {
    expect(component).toBeTruthy();
  });
});
