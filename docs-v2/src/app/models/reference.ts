import type { Callable, Declaration, Property } from './specification';

export type Member = Property | Callable | { name: string; description?: string };
export type Category = 'Properties' | 'Methods' | 'Events' | 'Functions' | 'Items';

export interface MemberGroup {
  title: Category;
  icon: string;
  members: Member[];
}

export function MemberGroups(declaration: Declaration): MemberGroup[] {
  if ('type' in declaration) return [];

  const groups: MemberGroup[] = [
    { title: 'Items', icon: 'bi-list-ul', members: declaration.items?.map(name => ({ name })) ?? [] },
    { title: 'Properties', icon: 'bi-box-fill', members: declaration.properties },
    { title: 'Methods', icon: 'bi-toggle2-on', members: declaration.methods },
    { title: 'Events', icon: 'bi-lightning-charge-fill', members: declaration.events },
    { title: 'Functions', icon: 'bi-braces', members: declaration.functions },
  ];
  return groups.filter(group => group.members.length);
}
